% Run in MATLAB. Select the folder containing the four WAV files.
folder = uigetdir(pwd, 'Select folder with input.wav, output.wav and both HRIR files');
if isequal(folder,0), return; end
names = {'input.wav','L40e045a.wav','R40e045a.wav','output.wav'};
sizes = [220500 2;512 1;512 1;221011 2];
data = cell(1,4);
for k=1:4
    file = fullfile(folder,names{k});
    [v,fs] = audioread(file,'native');
    assert(fs==44100 && isa(v,'int16') && isequal(size(v),sizes(k,:)), ...
        'Unexpected sample rate, format or dimensions for %s',names{k});
    data{k}=double(v);
end
% Truncate the stereo average toward zero as in the C implementation.
mono=fix(sum(data{1},2)/2);
ref=zeros(221011,2);
for ear=1:2
    % Full FIR including 511 tail frames. Round half away from zero.
    acc=conv(mono,data{ear+1},'full');
    ref(:,ear)=min(32767,max(-32768,round(acc/32768)));
end
err=abs(data{4}-ref);
tol=1;
status='FAIL';
if all(err(:)<=tol), status='PASS'; end
report=sprintf(['DM8168 spatial40 Q15, 44100 Hz, 512 taps\n' ...
    'Frames=221011, samples=442022, tail=511 frames\n' ...
    'Max error (LSB) L=%d R=%d total=%d\n' ...
    'Body max=%d, tail max=%d, mean absolute error=%.9f LSB\n' ...
    'Nonzero=%d, over tolerance(%d LSB)=%d, %s\n'], ...
    max(err(:,1)),max(err(:,2)),max(err(:)),max(max(err(1:220500,:))), ...
    max(max(err(220501:end,:))),mean(err(:)),nnz(err),tol,nnz(err>tol),status);
fprintf('%s',report);
fid=fopen(fullfile(folder,'matlab_dsp_comparison.txt'),'w');
assert(fid>=0,'Cannot write report in selected folder');
fprintf(fid,'%s',report);
fclose(fid);
