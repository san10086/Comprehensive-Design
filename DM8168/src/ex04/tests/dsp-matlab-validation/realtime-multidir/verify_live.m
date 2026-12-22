% Run after extracting the export ZIP. Each run starts with zero FIR history.
root = fileparts(mfilename('fullpath'));
codes = load(fullfile(root,'directions.txt'));
codes = codes(:);
assert(isequal(codes,[32400;32490;32580;46845;54250]) || isequal(codes,46845));
N = 431*1024;
fid = fopen(fullfile(root,'comparison.csv'),'w');
assert(fid>=0,'Cannot create comparison.csv');
try
    fprintf(fid,'direction,elevation,azimuth,frames,samples,input_rms_lsb,max_L_lsb,max_R_lsb,max_lsb,mae_lsb,nonzero,over_1_lsb,status\n');
    passed = true;
    for k=1:numel(codes)
        el=floor(codes(k)/360)-90;
        az=mod(codes(k),360);
        tag=sprintf('el%d_az%03d',el,az);
        names={[tag '_input.wav'],[tag '_output.wav'], ...
            sprintf('L%de%03da.wav',el,az),sprintf('R%de%03da.wav',el,az)};
        dims=[N 2; N 2; 512 1; 512 1];
        v=cell(1,4);
        for j=1:4
            [pcm,fs]=audioread(fullfile(root,names{j}),'native');
            assert(fs==44100 && isa(pcm,'int16') && isequal(size(pcm),dims(j,:)),names{j});
            v{j}=double(pcm);
        end
        mono=fix(sum(v{1},2)/2);
        level=sqrt(mean(mono.^2));
        assert(level>0 && any(v{2}(:)~=0),'Silent input or output');
        ref=zeros(N,2);
        for ear=1:2
            % Continuous convolution across all blocks. No final zero flush.
            acc=conv(mono,v{ear+2},'full');
            ref(:,ear)=max(-32768,min(32767,round(round(acc(1:N))/32768)));
        end
        err=abs(v{2}-ref);
        peak=max(err,[],1);
        over=nnz(err>1);
        status='PASS';
        if over>0, status='FAIL'; passed=false; end
        line=sprintf('%s,%d,%d,%d,%d,%.3f,%d,%d,%d,%.9f,%d,%d,%s\n', ...
            tag,el,az,N,numel(err),level,peak(1),peak(2),max(peak),mean(err(:)),nnz(err),over,status);
        fprintf('%s',line);
        fprintf(fid,'%s',line);
    end
catch problem
    fclose(fid);
    rethrow(problem);
end
assert(fclose(fid)==0);
assert(passed,'NUMERIC_FAIL: inspect comparison.csv');
fprintf('NUMERIC_OK directions=%d\n',numel(codes));
